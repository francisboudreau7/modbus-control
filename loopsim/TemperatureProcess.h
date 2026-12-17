#pragma once

#include "FlowProcess.h" // ValveCharacteristic
#include "ProcessModel.h"

#include <deque>
#include <random>
#include <utility>

namespace mbloop {

/// Fixed constants of temperature loop 301 (see docs/LOOP_SIMULATOR.md). The steam valve and
/// coil coefficients are chosen by the implementation to meet the sizing targets below and are
/// documented in the guide.
namespace loop301 {
inline constexpr double kStepS = 0.010;          ///< integration step
inline constexpr double kTankVolumeL = 40.0;     ///< TK-301 water volume (stirred, constant)
inline constexpr double kPipeVolumeL = 5.0;      ///< outlet pipe TK-301 -> TT-301 (15 s at 20 L/min)
inline constexpr double kTtRangeLoC = 0.0;       ///< TT-301 range 0..100 degC
inline constexpr double kTtRangeHiC = 100.0;
inline constexpr double kBoilingC = 100.0;       ///< the water temperature is clamped here
inline constexpr double kLatentHeatJkg = 2.2e6;  ///< steam latent heat
inline constexpr double kWaterCpJkgK = 4186.0;
inline constexpr double kRangeability = 50.0;    ///< equal-percentage TV-301
inline constexpr double kNoisePeriodS = 0.100;   ///< TT-301 noise sample period
} // namespace loop301

/// Settings of temperature loop 301 (scenario "settings" keys in brackets).
struct TemperatureParams {
    double inletTempC = 15.0;       ///< inlet water temperature, 0..50 degC ("inletTempC", disturbance slot 0)
    double throughFlowLpm = 20.0;   ///< water through TK-301, 5..40 L/min ("throughFlowLpm", slot 1)
    double steamPressureBar = 3.0;  ///< steam supply pressure, 0..6 bar ("steamPressureBar", slot 2)
    ValveCharacteristic characteristic = ValveCharacteristic::Linear; ///< TV-301 ("valveCharacteristic", choice 0 linear / 1 equal %)
    double strokeS = 5.0;           ///< TV-301 full-stroke time, 0..60 s ("strokeS")
    double coilLagS = 30.0;         ///< steam coil metal lag, 0..120 s ("coilLagS")
    double thermowellS = 10.0;      ///< TT-301 thermowell lag, 0..60 s ("thermowellS")
    double ttNoisePct = 0.05;       ///< TT-301 noise amplitude, uniform [-n, +n] %, 0..5 ("ttNoisePct")
    friend bool operator==(const TemperatureParams &, const TemperatureParams &) = default;
};

/// Instantaneous values of temperature loop 301.
struct TemperatureState {
    double timeS = 0.0;
    double commandPct = 0.0;      ///< TIC-301 OUT
    double stemPct = 0.0;         ///< TV-301 position
    double steamFlowKgH = 0.0;    ///< steam through TV-301 (FT-302 in the control strategies)
    double steamHeatKw = 0.0;     ///< heat released by the steam
    double coilHeatKw = 0.0;      ///< heat into the water (after the coil lag)
    double tankTempC = 0.0;       ///< TK-301 water (= outlet) temperature
    double sensorTempC = 0.0;     ///< temperature at TT-301 (after the pipe delay), before the thermowell
    double pipeDelayS = 0.0;      ///< current transport delay kPipeVolumeL / throughFlow
    double inletTempC = 0.0;      ///< inlet temperature (TT-303 in the control strategies)
    bool boiling = false;         ///< tankTempC clamped at kBoilingC
    double pvPct = 0.0;           ///< TT-301 output, 0..100 % of range
};

/// Temperature loop 301: water flows through the stirred tank TK-301 (inlet temperature Ti,
/// through-flow F) and is heated by a steam coil fed by TV-301 (fail closed); the outlet pipe
/// carries it to TT-301 in a thermowell. TT-301 is measurement 0 (0..100 degC), TV-301 actuator 0.
/// Slow (a step settles in a few minutes) with a dead time that grows at low flow.
///
/// Physics (y = stem / 100):
/// - steam flow ms = Cs f(y) Ps (choked flow, proportional to the supply pressure); steam heat
///   Qs = ms * kLatentHeatJkg; the heat into the water Qc follows Qs through a first-order lag
///   coilLagS (the coil metal);
/// - tank energy balance: V rho c dT/dt = F rho c (Ti - T) + Qc (rho = 1 kg/L), explicit Euler with
///   kStepS; T clamped at kBoilingC (boiling flag) and not below 0;
/// - the outlet pipe delays T by kPipeVolumeL / F (a plug-flow buffer that follows a flow change:
///   the delay grows at low flow);
/// - TT-301: thermowell first-order lag thermowellS on the delayed temperature, plus noise (new
///   value every kNoisePeriodS, before the lag as for LT-101), output % of range clamped 0..100.
/// - stem: moves toward the command at most 100 / strokeS % per second.
/// Sizing targets with the default settings (linear TV-301): OUT 50 % gives about 55-60 degC,
/// OUT 100 % stays just below boiling; steady gain falls as the through-flow rises
/// (dT = Qc / (F rho c)); the tank time constant V / F is 2 minutes at 20 L/min.
/// resetSpPct = the steady PV for that OUT (the PV right after reset); steadyPvPct from the energy balance (clamped at boiling, not at the range).
class TemperatureProcess : public ProcessModel
{
public:
    explicit TemperatureProcess(quint32 seed = 1);

    const TemperatureParams &params() const;
    void setParams(const TemperatureParams &params); ///< clamped, state untouched
    const TemperatureState &state() const;
    /// Steady tank temperature in degC for these settings and stem position (tests, guide numbers).
    static double steadyTempC(const TemperatureParams &params, double stemPct);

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
    TemperatureParams m_params;
    TemperatureState m_state;
    std::mt19937 m_rng;
    /// Plug-flow pipe: segments (temperature degC, volume L), oldest first; the total volume
    /// stays kPipeVolumeL.
    std::deque<std::pair<double, double>> m_pipe;
    double m_lagPct = 0.0;   ///< thermowell state, % of range (noise included)
    double m_noisePct = 0.0;
    int m_noiseSteps = 0;
};

} // namespace mbloop
