#include "LevelProcess.h"

#include "LevelPhysics.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mbloop {

using namespace loop101;
using level_detail::clampd;
using level_detail::clampedParams;
using level_detail::fcvFlow;
using level_detail::pipeSteps;
using level_detail::pumpFlowM3s;

LevelProcess::LevelProcess(quint32 seed) : m_seed(seed), m_rng(seed) {}

void LevelProcess::resizePipe(std::size_t n, double padValue)
{
    while (m_pipe.size() > n)
        m_pipe.pop_front();
    if (m_pipe.size() < n) {
        const double pad = m_pipe.empty() ? padValue : m_pipe.front();
        m_pipe.insert(m_pipe.begin(), n - m_pipe.size(), pad);
    }
}

void LevelProcess::refreshPv()
{
    m_state.pvPct = std::clamp(m_lagPct, 0.0, 100.0);
}

const LoopParams &LevelProcess::params() const { return m_params; }

void LevelProcess::setParams(const LoopParams &params)
{
    m_params = clampedParams(params);
    resizePipe(pipeSteps(m_params.deadTimeS), m_state.qFcv);
    if (m_params.deadTimeS <= 0.0)
        m_pipe.clear();
}

void LevelProcess::setLevelM(double h)
{
    h = clampd(h, 0.0, kOverflowLevelM);
    m_state.levelM = h;
    m_lagPct = 100.0 * h / kTankHeightM;
    refreshPv();
}

void LevelProcess::fillPipe()
{
    const double q = fcvFlow(m_state.stemPct, m_params.pumpSpeedPct);
    m_state.qFcv = q;
    m_pipe.assign(pipeSteps(m_params.deadTimeS), q);
}

LoopState LevelProcess::physicalState() const { return m_state; }

ProcessKind LevelProcess::kind() const { return ProcessKind::Level; }
const char *LevelProcess::title() const { return QT_TRANSLATE_NOOP("mbloop::Process", "Level loop 101"); }
QString LevelProcess::regulatorTag() const { return QStringLiteral("LIC-101"); }

QList<ParamSpec> LevelProcess::paramSpecs() const
{
    LoopParams d;
    QList<ParamSpec> specs;
    {
        ParamSpec s;
        s.key = QStringLiteral("pumpSpeedPct");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "P-101 speed");
        s.unit = QStringLiteral("%");
        s.min = 0.0;
        s.max = 100.0;
        s.defaultValue = d.pumpSpeedPct;
        s.sliderStep = 1.0;
        s.decimals = 0;
        s.disturbanceSlot = 0;
        s.objectName = QStringLiteral("pumpSlider");
        specs.append(s);
    }
    {
        ParamSpec s;
        s.key = QStringLiteral("hvOpeningPct");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "HV-102 opening");
        s.unit = QStringLiteral("%");
        s.min = 0.0;
        s.max = 100.0;
        s.defaultValue = d.hvOpeningPct;
        s.sliderStep = 1.0;
        s.decimals = 0;
        s.disturbanceSlot = 1;
        s.objectName = QStringLiteral("hvSlider");
        specs.append(s);
    }
    {
        ParamSpec s;
        s.key = QStringLiteral("outletPumpLpm");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "P-102 flow");
        s.unit = QStringLiteral("L/min");
        s.min = 0.0;
        s.max = 300.0;
        s.defaultValue = d.outletPumpLpm;
        s.sliderStep = 1.0;
        s.decimals = 0;
        s.disturbanceSlot = 2;
        s.objectName = QStringLiteral("outletFlowSlider");
        specs.append(s);
    }
    {
        ParamSpec s;
        s.key = QStringLiteral("outletMode");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "Outlet device");
        s.min = 0.0;
        s.max = 1.0;
        s.defaultValue = 0.0;
        s.choices = {QT_TRANSLATE_NOOP("mbloop::Process", "Hand valve HV-102"),
                     QT_TRANSLATE_NOOP("mbloop::Process", "Pump P-102")};
        s.inWindow = false;
        specs.append(s);
    }
    auto numberSetting = [&specs](const char *key, const char *label, const QString &unit, double max,
                                  double def, double step, int decimals) {
        ParamSpec s;
        s.key = QString::fromLatin1(key);
        s.label = label;
        s.unit = unit;
        s.min = 0.0;
        s.max = max;
        s.defaultValue = def;
        s.sliderStep = step;
        s.decimals = decimals;
        s.inWindow = false;
        specs.append(s);
    };
    numberSetting("deadTimeS", QT_TRANSLATE_NOOP("mbloop::Process", "Dead time"), QStringLiteral("s"),
                  30.0, d.deadTimeS, 0.1, 1);
    numberSetting("ltNoisePct", QT_TRANSLATE_NOOP("mbloop::Process", "LT-101 noise"), QStringLiteral("%"),
                  5.0, d.ltNoisePct, 0.01, 2);
    numberSetting("ltDampingS", QT_TRANSLATE_NOOP("mbloop::Process", "LT-101 damping"),
                  QStringLiteral("s"), 60.0, d.ltDampingS, 0.1, 1);
    numberSetting("fcvStrokeS", QT_TRANSLATE_NOOP("mbloop::Process", "FCV-101 stroke time"),
                  QStringLiteral("s"), 120.0, d.fcvStrokeS, 0.1, 1);
    return specs;
}

double LevelProcess::param(const QString &key) const
{
    if (key == QLatin1String("pumpSpeedPct"))
        return m_params.pumpSpeedPct;
    if (key == QLatin1String("hvOpeningPct"))
        return m_params.hvOpeningPct;
    if (key == QLatin1String("outletPumpLpm"))
        return m_params.outletPumpLpm;
    if (key == QLatin1String("outletMode"))
        return m_params.outletMode == OutletMode::Pump ? 1.0 : 0.0;
    if (key == QLatin1String("deadTimeS"))
        return m_params.deadTimeS;
    if (key == QLatin1String("ltNoisePct"))
        return m_params.ltNoisePct;
    if (key == QLatin1String("ltDampingS"))
        return m_params.ltDampingS;
    if (key == QLatin1String("fcvStrokeS"))
        return m_params.fcvStrokeS;
    return std::numeric_limits<double>::quiet_NaN();
}

bool LevelProcess::setParam(const QString &key, double value)
{
    LoopParams p = m_params;
    if (key == QLatin1String("pumpSpeedPct"))
        p.pumpSpeedPct = value;
    else if (key == QLatin1String("hvOpeningPct"))
        p.hvOpeningPct = value;
    else if (key == QLatin1String("outletPumpLpm"))
        p.outletPumpLpm = value;
    else if (key == QLatin1String("outletMode"))
        p.outletMode = std::round(clampd(value, 0.0, 1.0)) >= 1.0 ? OutletMode::Pump : OutletMode::Valve;
    else if (key == QLatin1String("deadTimeS"))
        p.deadTimeS = value;
    else if (key == QLatin1String("ltNoisePct"))
        p.ltNoisePct = value;
    else if (key == QLatin1String("ltDampingS"))
        p.ltDampingS = value;
    else if (key == QLatin1String("fcvStrokeS"))
        p.fcvStrokeS = value;
    else
        return false;
    setParams(p);
    return true;
}

QList<MeasurementInfo> LevelProcess::measurements() const
{
    MeasurementInfo m;
    m.tag = QStringLiteral("LT-101");
    m.rangeLo = 0.0;
    m.rangeHi = 100.0;
    m.unit = QStringLiteral("%");
    m.decimals = 1;
    return {m};
}

double LevelProcess::measurementPct(int) const { return m_state.pvPct; }

QList<ActuatorInfo> LevelProcess::actuators() const
{
    ActuatorInfo a;
    a.tag = QStringLiteral("FCV-101");
    a.failClosed = true;
    return {a};
}

void LevelProcess::setCommand(int, double pct) { m_state.outPct = clampd(pct, 0.0, 100.0); }
double LevelProcess::command(int) const { return m_state.outPct; }
double LevelProcess::stemPct(int) const { return m_state.stemPct; }
void LevelProcess::setStemPct(int, double pct) { m_state.stemPct = clampd(pct, 0.0, 100.0); }
double LevelProcess::stepS() const { return kStepS; }

void LevelProcess::step()
{
    LoopState &st = m_state;

    // Stem moves toward OUT at the stroke rate.
    if (m_params.fcvStrokeS <= 0.0) {
        st.stemPct = st.outPct;
    } else {
        const double maxMove = 100.0 / m_params.fcvStrokeS * kStepS;
        const double d = st.outPct - st.stemPct;
        st.stemPct += std::clamp(d, -maxMove, maxMove);
    }
    st.stemPct = std::clamp(st.stemPct, 0.0, 100.0);

    const double s = m_params.pumpSpeedPct / 100.0;
    st.pumpPressureBar = kPumpMaxPressureBar * s * s;
    st.qFcv = fcvFlow(st.stemPct, m_params.pumpSpeedPct);

    const std::size_t n = pipeSteps(m_params.deadTimeS);
    if (n == 0) {
        m_pipe.clear();
        st.qIn = st.qFcv;
    } else {
        resizePipe(n, st.qFcv);
        m_pipe.push_back(st.qFcv);
        st.qIn = m_pipe.front();
        m_pipe.pop_front();
    }

    if (m_params.outletMode == OutletMode::Pump) {
        // Constant flow, but the empty tank cannot give more than what arrives.
        st.qHv = pumpFlowM3s(m_params);
        // The tank cannot give more than what it holds plus what arrives in this step.
        st.qHv = std::min(st.qHv, st.qIn + std::max(st.levelM, 0.0) * kTankAreaM2 / kStepS);
    } else {
        st.qHv = kHvCoefficient * (m_params.hvOpeningPct / 100.0) * std::sqrt(std::max(st.levelM, 0.0));
    }

    double h = st.levelM + (st.qIn - st.qHv) / kTankAreaM2 * kStepS;
    st.qOverflow = 0.0;
    if (h > kOverflowLevelM) {
        st.qOverflow = (h - kOverflowLevelM) * kTankAreaM2 / kStepS;
        h = kOverflowLevelM;
    }
    if (h < 0.0)
        h = 0.0;
    st.levelM = h;
    st.overflowing = st.qOverflow > 0.0;

    // The sensor noise enters before the transmitter damping, as on a real level transmitter:
    // the damping smooths it (and with it the PID's derivative action).
    const int noiseEvery = static_cast<int>(std::llround(kNoisePeriodS / kStepS));
    if (++m_noiseSteps >= noiseEvery) {
        m_noiseSteps = 0;
        const double u = static_cast<double>(m_rng()) / 4294967296.0; // [0, 1)
        m_noisePct = m_params.ltNoisePct * (2.0 * u - 1.0);
    }
    const double target = 100.0 * h / kTankHeightM + m_noisePct;
    if (m_params.ltDampingS <= 0.0)
        m_lagPct = target;
    else
        m_lagPct += (target - m_lagPct) * (1.0 - std::exp(-kStepS / m_params.ltDampingS));
    refreshPv();

    st.timeS += kStepS;
}

double LevelProcess::timeS() const { return m_state.timeS; }

void LevelProcess::reset(double outPct)
{
    outPct = clampd(outPct, 0.0, 100.0);
    m_state = LoopState{};
    m_state.outPct = outPct;
    m_state.stemPct = outPct;

    const double steady = LoopModel::steadyLevelM(m_params, outPct);
    // Pump outlet: no steady level (NaN), start at half the tank.
    const double h = std::isnan(steady) ? 0.5 * kTankHeightM : std::min(steady, kOverflowLevelM);
    m_state.levelM = h;
    m_state.pumpPressureBar = kPumpMaxPressureBar * std::pow(m_params.pumpSpeedPct / 100.0, 2);
    const double q = fcvFlow(outPct, m_params.pumpSpeedPct);
    m_state.qFcv = q;
    m_state.qIn = q;
    m_state.qHv = m_params.outletMode == OutletMode::Pump
                      ? pumpFlowM3s(m_params)
                      : kHvCoefficient * (m_params.hvOpeningPct / 100.0) * std::sqrt(h);

    m_pipe.assign(pipeSteps(m_params.deadTimeS), q);
    m_lagPct = 100.0 * h / kTankHeightM;
    m_noisePct = 0.0;
    m_noiseSteps = 0;
    refreshPv();
}

double LevelProcess::resetSpPct(double outPct) const
{
    if (m_params.outletMode == OutletMode::Pump)
        return 50.0; // the level starts at half the tank: SP = the starting level
    return outPct; // as LoopModel::reset: OUT = SP
}

double LevelProcess::steadyPvPct(double outPct) const
{
    const double h = LoopModel::steadyLevelM(m_params, outPct);
    if (std::isnan(h))
        return h;
    return 100.0 * h / kTankHeightM;
}

QList<StateValue> LevelProcess::stateValues() const
{
    const LoopState &s = m_state;
    QList<StateValue> v;
    auto add = [&v](const char *key, const char *label, double value, const char *unit, int decimals) {
        StateValue sv;
        sv.key = QString::fromLatin1(key);
        sv.label = label;
        sv.value = value;
        sv.unit = QString::fromLatin1(unit);
        sv.decimals = decimals;
        v.append(sv);
    };
    add("levelM", QT_TRANSLATE_NOOP("mbloop::Process", "Level"), s.levelM, "m", 3);
    add("qInLpm", QT_TRANSLATE_NOOP("mbloop::Process", "Qin"), s.qIn * 60000.0, "L/min", 1);
    add("qOutLpm", QT_TRANSLATE_NOOP("mbloop::Process", "Qhv"), s.qHv * 60000.0, "L/min", 1);
    add("overflowLpm", QT_TRANSLATE_NOOP("mbloop::Process", "Overflow"), s.qOverflow * 60000.0, "L/min", 1);
    add("pumpPressureBar", QT_TRANSLATE_NOOP("mbloop::Process", "Pump"), s.pumpPressureBar, "bar", 2);
    return v;
}

} // namespace mbloop
