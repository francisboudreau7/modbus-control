#pragma once

#include "LoopModel.h"
#include "ProcessModel.h"

#include <deque>
#include <random>

namespace mbloop {

/// Level loop 101 process (TK-102 -> P-101 -> FCV-101 -> pipe -> TK-101 -> HV-102 / P-102 /
/// overflow): exactly the physics documented on LoopModel (LoopModel.h), moved behind
/// ProcessModel. LT-101 is measurement 0 (range 0..100 %), FCV-101 actuator 0 (fail closed).
/// stepS() = loop101::kStepS.
///
/// Settings (ParamSpec keys = the scenario "settings" keys, ranges as LoopParams):
/// - "pumpSpeedPct" (P-101 speed, %, disturbance slot 0, object name "pumpSlider");
/// - "hvOpeningPct" (HV-102 opening, %, slot 1, "hvSlider");
/// - "outletPumpLpm" (P-102 flow, L/min 0..300, slot 2, "outletFlowSlider");
/// - "outletMode" (choice "Hand valve HV-102" / "Pump P-102", not in the window: scenario only);
/// - "deadTimeS", "ltNoisePct", "ltDampingS", "fcvStrokeS" (scenario only).
/// The window keeps the 1.4.1 bottom bar: HV-102 slider with the valve outlet, the outlet pump
/// flow slider with the pumped outlet.
/// resetSpPct: 50 % with the pumped outlet, OUT otherwise (OUT = SP at reset, as LoopModel::reset). steadyPvPct: 100 * steadyLevelM /
/// kTankHeightM (NaN with the pumped outlet).
class LevelProcess : public ProcessModel
{
public:
    explicit LevelProcess(quint32 seed = 1);

    /// Level-specific access (LoopModel facade, scenario files).
    const LoopParams &params() const;
    void setParams(const LoopParams &params); ///< clamped, state untouched
    void setLevelM(double h);                 ///< true level and LT lag (scenario load)
    void fillPipe();                          ///< dead-time buffer = current qFcv
    /// Physical part of LoopState (level, flows, pressure, stem, pv, overflow, time); the
    /// regulator fields are filled by LoopModel.
    LoopState physicalState() const;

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
    LoopParams m_params;
    LoopState m_state;
    quint32 m_seed = 1;
    std::mt19937 m_rng;
    std::deque<double> m_pipe;
    double m_lagPct = 0.0;
    double m_noisePct = 0.0;
    int m_noiseSteps = 0; ///< steps since the last noise sample

    void resizePipe(std::size_t n, double padValue);
    void refreshPv();
};

} // namespace mbloop
